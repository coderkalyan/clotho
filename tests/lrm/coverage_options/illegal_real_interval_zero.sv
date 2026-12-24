// Table 19-3: real_interval is the width of an interval, so it cannot be 0.
module t;
  bit x;
  covergroup cg;
    type_option.real_interval = 0.0;
    a: coverpoint x;
  endgroup
  cg g = new;
endmodule
