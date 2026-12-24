// 13.4.1: a function may return an unpacked array, by assigning the elements of
// its name or by returning an array variable.
module top;
  typedef int triple_t [3];
  triple_t r;

  function triple_t by_name(int base);
    for (int i = 0; i < 3; i++) by_name[i] = base + i;
  endfunction

  function triple_t by_return(int base);
    triple_t t;
    for (int i = 0; i < 3; i++) t[i] = base + i;
    return t;
  endfunction

  initial begin
    r = by_name(10);
    $display("name %0d %0d %0d", r[0], r[1], r[2]);
    r = by_return(20);
    $display("return %0d %0d %0d", r[0], r[1], r[2]);
  end
endmodule
