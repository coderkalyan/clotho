module test;
  real v = 1.5;
  initial begin
    if (v matches 1.5) $display("match");
  end
endmodule
