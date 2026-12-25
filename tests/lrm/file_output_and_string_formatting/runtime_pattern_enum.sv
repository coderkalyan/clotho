// %p in a format known only at run time prints the name of an enumeration value.
module runtime_pattern_enum;
  typedef enum {ON, OFF} switch_t;
  switch_t e;
  string fmt, s;

  initial begin
    e = OFF;
    fmt = "%p";
    $sformat(s, fmt, e);
    $display("[%s]", s);
  end
endmodule
