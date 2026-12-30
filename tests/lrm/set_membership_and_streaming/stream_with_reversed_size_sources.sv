// Ruling on 11.4.14.4: the whole source of a << unpack is reversed also if a range gets its size from a member, from
// a variable that overlaps an operand or through an argument, and if it is not the first range.
module top;
  typedef struct { byte tag; byte len; } header_t;
  header_t h;
  bit [15:0] v;
  byte n;
  byte a [];
  byte f [0:1];
  function automatic int same(byte value);
    return value;
  endfunction
  function automatic void show_and_clear_a();
    $display(" a %0d: %h %h", a.size(), a[0], a[1]);
    a.delete();
  endfunction
  initial begin
    h.len = 1;
    {<<8{h, a with [0 +: h.len]}} = 32'hA2_A1_02_77;
    $write("member %h %h", h.tag, h.len);
    show_and_clear_a();
    v = 1;
    {<<8{v[7:0], a with [0 +: v]}} = 24'hB2_B1_02;
    $write("overlap %h", v);
    show_and_clear_a();
    n = 1;
    {<<8{n, a with [0 +: same(n)]}} = 24'hC2_C1_02;
    $write("argument %h", n);
    show_and_clear_a();
    n = 1;
    {<<8{n, f with [0 +: 2], a with [0 +: n]}} = 40'hD2_D1_F2_F1_02;
    $write("second range %h %h %h", n, f[0], f[1]);
    show_and_clear_a();
  end
endmodule
