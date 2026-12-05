// The host surface is fixed: stdin through fs.readFileSync(0), stdout through
// process.stdout. Every other import, global or process property is rejected.
const fsOnly = "^(node:)?fs$";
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
        { selector: `CallExpression[callee.name='require'][arguments.0.value!=/${fsOnly}/]`, message: "Only fs may be required." },
        { selector: `ImportDeclaration[source.value!=/${fsOnly}/]`, message: "Only fs may be imported." },
        { selector: "ImportExpression", message: "Dynamic import is not allowed." },
        { selector: "MemberExpression[object.name='process'][property.name!=/^(stdout|exitCode|exit)$/]", message: "Only process.stdout, process.exit and process.exitCode are allowed." },
      ],
    },
  },
];
