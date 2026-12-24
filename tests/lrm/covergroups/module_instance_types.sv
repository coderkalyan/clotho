// A covergroup declared in a module is a different type in each instance of the
// module (6.22), so get_coverage() averages the covergroup instances of one
// module instance only. If the type were shared, both would print 18.75.
module m;
  bit [1:0] v;
  covergroup cg;
    cp: coverpoint v { bins b[] = {[0:3]}; }
  endgroup
  cg a = new;
  cg b = new;
endmodule
module top;
  m m0();
  m m1();
  initial begin
    m0.v = 1;
    m0.a.sample();
    m1.v = 2;
    m1.a.sample();
    m1.b.sample();
    $display("m0: a=%0.2f b=%0.2f type=%0.2f", m0.a.get_inst_coverage(), m0.b.get_inst_coverage(),
             m0.a.get_coverage());
    $display("m1: a=%0.2f b=%0.2f type=%0.2f", m1.a.get_inst_coverage(), m1.b.get_inst_coverage(),
             m1.a.get_coverage());
  end
endmodule
