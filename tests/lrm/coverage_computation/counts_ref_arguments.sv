// 19.8, 13.5.2: the two arguments are passed by reference, so they can be any variables,
// class properties, unpacked structure members or unpacked array elements of type int.
module t;
  class Box;
    int c, n;
  endclass
  typedef struct {
    int c;
    int n;
  } pair_t;
  int v;
  covergroup cg;
    cp: coverpoint v { bins b[] = {[0:1]}; }
  endgroup
  cg g = new;
  int q[$] = '{9, 9};
  Box o = new;
  pair_t s;
  initial begin
    automatic int ac = 9;
    automatic int an = 9;
    g.sample();
    void'(g.get_inst_coverage(q[0], q[1]));
    $display("queue elements %0d %0d", q[0], q[1]);
    void'(g.get_inst_coverage(o.c, o.n));
    $display("class properties %0d %0d", o.c, o.n);
    void'(g.get_inst_coverage(s.c, s.n));
    $display("structure members %0d %0d", s.c, s.n);
    void'(g.get_inst_coverage(ac, an));
    $display("automatic variables %0d %0d", ac, an);
  end
endmodule
