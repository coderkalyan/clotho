// The default replaces a formal whose actual argument is empty, blank or
// missing at the end of the list (22.5.1).
`define M(a=5, b=6, c=7) $display("%0d %0d %0d", a, b, c)
module t;
  initial begin
    `M(1, 2, 3);
    `M(, 2,);
    `M( , , 9);
    `M(1);
    `M();
  end
endmodule
