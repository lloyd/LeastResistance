// The host surface is fixed: stdin through fs.readFileSync(0), stdout through
// process.stdout, and a task's own library from the workspace. Every other
// import, global or process property is rejected.
// esquery ends a regex at its first slash, so the slash is spelled \x2f.
const fsOnly = "^((node:)?fs|\\.\\x2f[a-z0-9_]+(\\.js)?)$";
export default [
  {
    files: ["**/*.js"],
    languageOptions: {
      ecmaVersion: 2024,
      sourceType: "commonjs",
      globals: { require: "readonly", process: "readonly", console: "readonly" },
    },
    rules: {
      "no-undef": "error",
      "no-unused-vars": "error",
      "no-restricted-syntax": [
        "error",
        { selector: `CallExpression[callee.name='require'][arguments.0.value!=/${fsOnly}/]`, message: "Only fs and the task's library may be required." },
        { selector: `ImportDeclaration[source.value!=/${fsOnly}/]`, message: "Only fs and the task's library may be imported." },
        { selector: "ImportExpression", message: "Dynamic import is not allowed." },
        { selector: "MemberExpression[object.name='process'][property.name!=/^(stdout|exitCode|exit)$/]", message: "Only process.stdout, process.exit and process.exitCode are allowed." },
      ],
    },
  },
];
