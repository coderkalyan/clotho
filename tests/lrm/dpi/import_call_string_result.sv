// 35.5.5, H.8.10: an import returns a string. strchr returns a pointer into memory that
// belongs to C, here holding "AAA". size_t is taken as 64 bits wide.
module t;
  import "DPI-C" function chandle calloc(input longint unsigned n, input longint unsigned size);
  import "DPI-C" function chandle memset(input chandle p, input int c, input longint unsigned n);
  import "DPI-C" function string strchr(input chandle p, input int c);
  chandle p;
  string s;
  initial begin
    p = calloc(8, 1);
    void'(memset(p, 65, 3));
    s = strchr(p, 65);
    $display("result %s %0d", s, s.len());
  end
endmodule
