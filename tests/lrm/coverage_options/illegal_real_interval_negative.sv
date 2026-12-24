// Table 19-3: real_interval is the width of an interval, so it cannot be negative.
module t;
  real v;
  covergroup cg;
    a: coverpoint v {
      type_option.real_interval = -0.5;
      bins b[] = {[0.0:1.0]};
    }
  endgroup
  cg g = new;
endmodule
