// 6.18: a type identifier cannot be referenced hierarchically.
module top;
  typedef logic [4:0] word_t;

  if (1) begin : g
    top.word_t w;
  end

  initial begin
    #1;
    $display("done");
  end
endmodule
