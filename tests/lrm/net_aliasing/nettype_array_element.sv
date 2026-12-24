// An element of an array of nets of a nettype is a whole net, not a part of
// one, so it may be aliased.
module top;
  nettype logic [3:0] n_t;
  n_t arr [0:1];
  n_t p;
  assign p = 4'd6;
  alias arr[1] = p;

  initial begin
    #1 $display("arr[1]=%0d", arr[1]);
    $finish;
  end
endmodule
