// 16.12.17: accept_on and reject_on may be used inside a recursive property.
// The attempt from tick 0 is accepted at tick 3, the one from tick 6 rejected at
// tick 8, and the one from tick 10 fails by itself at tick 11.
module top;
  bit clk;
  logic go, ok, stop, kill;
  int t;
  bit [0:11] fail;

  bit [0:11] gos   = 12'b100000100010;
  bit [0:11] oks   = 12'b111100111010;
  bit [0:11] stops = 12'b000100000000;
  bit [0:11] kills = 12'b000000001000;

  property always_unless(property p, bit accept, reject);
    accept_on (accept) reject_on (reject)
      (p and (1'b1 |=> always_unless(p, accept, reject)));
  endproperty

  a1: assert property (@(posedge clk) go |-> always_unless(ok, stop, kill))
    else fail[t] = 1;

  initial begin
    for (t = 0; t < 12; t++) begin
      go = gos[t];
      ok = oks[t];
      stop = stops[t];
      kill = kills[t];
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("fail %b", fail);
  end
endmodule
