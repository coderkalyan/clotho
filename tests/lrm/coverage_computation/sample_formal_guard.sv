// 19.8.1: a sample() formal may be used in a conditional guard, of a coverpoint, a bin or
// a cross.
module t;
  covergroup cg with function sample (int v, bit en);
    p: coverpoint v iff (en) { bins b[] = {[0:1]}; }
    q: coverpoint v { bins lo = {0}; bins hi = {1} iff (en); }
    a: coverpoint v { bins b[] = {[0:1]}; }
    b: coverpoint v { bins any = {[0:1]}; }
    ab: cross a, b iff (en);
  endgroup
  cg g = new;
  task hit(int v, bit en);
    g.sample(v, en);
    $display("v %0d en %0d: coverpoint %0.2f bin %0.2f cross %0.2f", v, en,
             g.p.get_inst_coverage(), g.q.get_inst_coverage(), g.ab.get_inst_coverage());
  endtask
  initial begin
    hit(1, 0);
    hit(0, 0);
    hit(1, 1);
  end
endmodule
