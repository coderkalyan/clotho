// 18.13.1: each call returns a new 32-bit number, also when one expression
// holds two calls.
module top;
  bit [63:0] addr, seen_1, seen_0;
  bit        halves_differ;

  initial begin
    repeat (100) begin
      addr = {$urandom, $urandom()};
      seen_1 |= addr;
      seen_0 |= ~addr;
      if (addr[63:32] != addr[31:0]) halves_differ = 1;
    end
    $display("bits seen 1: %h", seen_1);
    $display("bits seen 0: %h", seen_0);
    $display("halves differ: %b", halves_differ);
  end
endmodule
