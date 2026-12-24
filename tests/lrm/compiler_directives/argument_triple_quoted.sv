// A comma, right parenthesis or single " in a triple-quoted string does not end
// an actual argument (22.5.1).
`define TEXTS(x, y) $display(x, y)
module t;
  initial `TEXTS("""a,"b)""", "c");
endmodule
