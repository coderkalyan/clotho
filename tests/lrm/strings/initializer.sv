// The initial value may be a literal, "", or an expression of string type.
module t;
  parameter string default_name = "John Smith";
  string from_literal = "abc";
  string from_empty = "";
  string from_parameter = default_name;
  string from_expression = {default_name, "!"};
  initial begin
    $display("[%s] %0d", from_literal, from_literal.len());
    $display("[%s] %0d", from_empty, from_empty.len());
    $display("[%s] %0d", from_parameter, from_parameter.len());
    $display("[%s] %0d", from_expression, from_expression.len());
  end
endmodule
