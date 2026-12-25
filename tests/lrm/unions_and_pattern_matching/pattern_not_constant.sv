module test;
  int v = 3;
  int k = 3;
  initial begin
    if (v matches k) $display("match");
  end
endmodule
