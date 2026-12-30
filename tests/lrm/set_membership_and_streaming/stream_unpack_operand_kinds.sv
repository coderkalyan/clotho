// Ruling on 11.4.14.4: a range sees the new value of a member or an element of an operand before it.
// aa[7] does not exist before the assignment, and the range reads it as aa[k].
module stream_unpack_operand_kinds;
  typedef struct {
    bit [7:0] tag;
    bit [7:0] len;
  } header_t;

  header_t  h;
  bit [7:0] arr[0:1];
  bit [7:0] x, y;
  bit [7:0] aa[int];
  int       k;
  bit [7:0] f[0:2];

  initial begin
    h.len = 8'h01;
    {>>{h, f with [0 +: h.len]}} = 32'h77_02_A1_A2;
    $display("struct: %h %h f=%h %h %h", h.tag, h.len, f[0], f[1], f[2]);

    f = '{default: 8'h00};
    arr[1] = 8'h01;
    {>>{arr, f with [0 +: arr[1]]}} = 32'h05_02_B1_B2;
    $display("array: %h %h f=%h %h %h", arr[0], arr[1], f[0], f[1], f[2]);

    f = '{default: 8'h00};
    y = 8'h01;
    {>>{{x, y}, f with [0 +: y]}} = 32'h06_02_C1_C2;
    $display("concatenation: %h %h f=%h %h %h", x, y, f[0], f[1], f[2]);

    f = '{default: 8'h00};
    k = 7;
    {>>{aa[7], f with [0 +: aa[k]]}} = 24'h02_D1_D2;
    $display("associative: num=%0d %h f=%h %h %h",
             aa.num(), aa[7], f[0], f[1], f[2]);
  end
endmodule
