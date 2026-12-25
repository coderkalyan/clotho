// An actual argument may use the macro itself, and its expansion brings no new
// uses of the formals to the outer macro (22.5.1): b + 1 + 42 + a.
`define TOP(a,b) a + b
module t;
  int a = 100;
  int b = 1000;
  initial $display("%0d", `TOP( `TOP(b,1), `TOP(42,a) ));
endmodule
