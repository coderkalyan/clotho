// 19.7.1, Table 19-4: real_interval is the one type option that is a default for the
// coverpoints. A coverpoint may set its own, here also back to 1.0. [0.0:2.0] is divided
// into 2.0 / real_interval bins (19.5.1).
module t;
  real v;
  covergroup plain;
    a: coverpoint v { bins b[] = {[0.0:2.0]}; }
  endgroup
  covergroup half;
    type_option.real_interval = 0.5;
    a: coverpoint v { bins b[] = {[0.0:2.0]}; }
    b: coverpoint v { type_option.real_interval = 1.0; bins b[] = {[0.0:2.0]}; }
    c: coverpoint v { type_option.real_interval = 0.25; bins b[] = {[0.0:2.0]}; }
  endgroup
  plain p;
  half h;
  real r;
  int covered, total;
  initial begin
    p = new;
    h = new;
    r = p.a.get_inst_coverage(covered, total);
    $display("default: %0.2f, %0d bins", plain::a::type_option.real_interval, total);
    r = h.a.get_inst_coverage(covered, total);
    $display("inherited: %0.2f, %0d bins", half::a::type_option.real_interval, total);
    r = h.b.get_inst_coverage(covered, total);
    $display("own, 1.0: %0.2f, %0d bins", half::b::type_option.real_interval, total);
    r = h.c.get_inst_coverage(covered, total);
    $display("own, 0.25: %0.2f, %0d bins", half::c::type_option.real_interval, total);
  end
endmodule
