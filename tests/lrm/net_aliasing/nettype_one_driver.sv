// Nets of a nettype without a resolution function may be aliased as long as
// the joined net has one driver.
module top;
  nettype logic [3:0] n_t;
  n_t p, q;
  assign p = 4'd5;
  alias p = q;

  initial begin
    #1 $display("q=%0d", q);
    $finish;
  end
endmodule
