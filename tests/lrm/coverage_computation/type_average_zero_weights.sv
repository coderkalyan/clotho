// 19.11.3, 19.11: when the option.weight of all instances is 0, the average has a zero
// denominator although the bins are covered. The type coverage is then 0.0, or 100.0 when
// type_option.weight is 0 too, and both arguments are set to 0.
module t;
  int v;
  int c = 9, n = 9;
  covergroup co;
    option.weight = 0;
    cp: coverpoint v { bins b = {0}; }
  endgroup
  covergroup cz;
    option.weight = 0;
    type_option.weight = 0;
    cp: coverpoint v { bins b = {0}; }
  endgroup
  covergroup ci;
    p: coverpoint v { option.weight = 0; bins b = {0}; }
    q: coverpoint v {
      option.weight = 0;
      type_option.weight = 0;
      bins b = {0};
    }
    pq: cross p, q { option.weight = 0; }
  endgroup
  co o = new;
  cz z = new;
  ci i = new;
  task show(string s, real r);
    $display("%s %0.2f %0d %0d", s, r, c, n);
    c = 9;
    n = 9;
  endtask
  real r;
  initial begin
    o.sample();
    z.sample();
    i.sample();
    r = co::get_coverage(c, n);
    show("covergroup", r);
    r = cz::get_coverage(c, n);
    show("covergroup, type_option.weight 0", r);
    r = ci::p::get_coverage(c, n);
    show("coverpoint", r);
    r = ci::q::get_coverage(c, n);
    show("coverpoint, type_option.weight 0", r);
    r = ci::pq::get_coverage(c, n);
    show("cross", r);
  end
endmodule
