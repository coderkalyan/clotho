// The legal counterpart of empty_format_argument: the empty argument follows
// the one that supplies the value.
module top;
  logic [7:0] v = 8'h15;
  initial begin
    $display("%d", v,, v);
  end
endmodule
