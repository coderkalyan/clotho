// 11.4.14.4, Table 7-1: a range past the end packs nonexistent entries, x if 4-state and 0 if 2-state.
module top;
  logic [7:0] four_state [$] = '{8'h11, 8'h22};
  byte two_state [$] = '{8'h33, 8'h44};
  byte after = 8'h55;
  logic [39:0] r;
  initial begin
    r = {>>{four_state with [0:3], after}};
    $display("%h", r);
    r = {>>{two_state with [0:3], after}};
    $display("%h", r);
  end
endmodule
