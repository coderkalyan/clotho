// 20.6.1: the argument may be a data type written in place.
module top;
  initial begin
    $display("keyword: %s", $typename(shortint));
    $display("vector: %s", $typename(logic [7:0]));
  end
endmodule
