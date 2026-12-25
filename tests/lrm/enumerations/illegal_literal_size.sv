// 6.19: a sized literal of another size than the base type is an error, though in range.
module top;
  enum bit [3:0] {gold = 3'h5} medal;
  initial $display("done");
endmodule
