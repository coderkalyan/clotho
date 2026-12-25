// 14.16, Syntax 14-5: the target of a drive may be a member of a structure, and
// only that member is written. The assignments made at 7 to other members hold
// when the drives mature at 15.
module t;
  typedef struct packed { logic [3:0] hi; logic [3:0] lo; } pair_t;
  typedef struct { int n; int k; } rec_t;
  bit clk;
  pair_t p = 0, d = 0;
  rec_t u = '{1, 2};
  clocking cb @(posedge clk);
    output p, d, u;
  endclocking
  initial repeat (4) #5 clk = !clk;
  initial begin
    @(cb);
    cb.p.lo <= ##1 5;
    cb.d.hi[2] <= ##1 1;
    cb.u.n <= ##1 7;
    #2;
    p.hi = 4'ha;
    u.k = 8;
    #9;
    $display("packed: %h", p);
    $display("bit of a member: %b", d);
    $display("unpacked: %0d %0d", u.n, u.k);
  end
endmodule
