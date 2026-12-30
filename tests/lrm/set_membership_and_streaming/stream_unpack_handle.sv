// Ruling on 11.4.14.4: a range sees the new value of an operand through another handle to the same object.
// h1 and h2 refer to the same object, and h3 refers to a different one.
module stream_unpack_handle;
  class Header;
    bit [7:0] n;
  endclass

  Header    h1, h2, h3;
  bit [7:0] f[0:2];

  initial begin
    h1 = new;
    h2 = h1;
    h3 = new;
    h3.n = 8'h01;

    h1.n = 8'h01;
    {>>{h1.n, f with [0 +: h2.n]}} = 24'h02_A1_A2;
    $display("same object: n=%h f=%h %h %h", h1.n, f[0], f[1], f[2]);

    f = '{default: 8'h00};
    h1.n = 8'h01;
    {>>{h1.n, f with [0 +: h3.n]}} = 24'h02_B1_B2;
    $display("other object: n=%h f=%h %h %h", h1.n, f[0], f[1], f[2]);
  end
endmodule
