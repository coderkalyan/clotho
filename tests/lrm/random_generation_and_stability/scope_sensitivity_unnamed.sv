// 9.4.2.2, 18.12: @* waits on every variable that the statement passes to a call, also on an
// argument of std::randomize() that no constraint names.
module top;
  int u, y, x;
  time ran_at;

  always @* begin
    void'(std::randomize(u, y) with { y == x; });
    ran_at = $time;
  end

  initial begin
    #1 x = 4;
    #1 u = 7;
    #1 $display("%0d", ran_at);
  end
endmodule
