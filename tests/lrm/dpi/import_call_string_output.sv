// 35.5.6, H.8.10: an import writes an output string. strtol stores where the number ends,
// in memory that belongs to C, here holding "AAA". long and size_t are taken as 64 bits wide.
module t;
  import "DPI-C" function chandle calloc(input longint unsigned n, input longint unsigned size);
  import "DPI-C" function chandle memset(input chandle p, input int c, input longint unsigned n);
  import "DPI-C" function longint strtol(input chandle p, output string rest, input int radix);
  chandle p;
  string rest;
  longint value;
  initial begin
    p = calloc(8, 1);
    void'(memset(p, 65, 3));
    value = strtol(p, rest, 10);
    $display("decimal %0d %s %0d", value, rest, rest.len());
    value = strtol(p, rest, 16);
    $display("hexadecimal %0d %0d", value, rest.len());
  end
endmodule
