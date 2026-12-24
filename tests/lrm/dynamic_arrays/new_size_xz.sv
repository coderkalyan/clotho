// 7.5.1, 6.11.2: the size operand is a longint, a 2-state type, so its x and z bits
// become 0.
module test;
  int d[];
  logic [3:0] n;
  initial begin
    n = 4'b0x10;
    d = new[n];
    $display("%0d", d.size());
    n = 4'b01z0;
    d = new[n];
    $display("%0d", d.size());
    n = 4'bxxxx;
    d = new[n];
    $display("%0d", d.size());
  end
endmodule
