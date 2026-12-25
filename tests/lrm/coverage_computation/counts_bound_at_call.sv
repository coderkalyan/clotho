// 19.8: the counts are passed by reference. 13.5.2: a reference names its variable when the call is
// made, so an index that the call also assigns is read before it changes.
module t;
  int v;
  covergroup cg;
    coverpoint v { bins b[] = {[0:3]}; }
  endgroup
  cg c = new;
  int i, a [4];
  real r;
  initial begin
    v = 1; c.sample();
    v = 2; c.sample();
    r = c.get_inst_coverage(i, a[i]);
    $display("%0d %0d %0d %0d %0d", i, a[0], a[1], a[2], a[3]);
  end
endmodule
