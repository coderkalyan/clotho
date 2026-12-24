// 27.3, 27.4: a module in a loop block has its own process, variable and parameter per instance.
module sub #(parameter P = 0);
  int n = 0;
  initial begin
    #(P) n = n + P;
    $display("%m %0d", n);
  end
endmodule

module top;
  for (genvar i = 1; i < 4; i++) begin : g
    sub #(i) dut();
  end
endmodule
