module test;
  int a [2] = '{1, 2};
  initial begin
    if (a matches '{1, .n}) $display("match");
  end
endmodule
