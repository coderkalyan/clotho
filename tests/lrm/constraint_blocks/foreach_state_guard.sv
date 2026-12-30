// 18.5.7.1, 18.5.12: a guard that is false for one element does not hide the others.
module t;
 class R; rand bit [3:0] addr; R prev[$]; R all[2];
  constraint k { foreach (all[i]) all[i] != null -> addr > all[i].addr; } endclass
 initial begin R r; int ok; r = new; r.all[1] = new; r.all[1].addr = 14; ok = r.randomize(); $display("%0d %0d want 15", ok, r.addr);
  r.all[0] = new; r.all[0].addr = 1; ok = r.randomize(); $display("%0d %0d want 15", ok, r.addr); end endmodule
