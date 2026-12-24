// 19.11: $get_coverage is 100.0 in a design that does not even declare a covergroup.
module t;
  initial $display("%0.2f", $get_coverage());
endmodule
