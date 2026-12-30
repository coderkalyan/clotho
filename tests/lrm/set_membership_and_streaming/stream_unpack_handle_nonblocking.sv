// Ruling on 11.4.14.4: under <= too, a range sees the new value of an operand through another handle to the same
// object. The object itself changes only at the update (10.4.2).
module stream_unpack_handle_nonblocking;
  class Header;
    bit [7:0] n;
  endclass

  Header    h1, h2;
  bit [7:0] f[0:2];

  initial begin
    h1 = new;
    h2 = h1;
    h1.n = 8'h01;
    {>>{h1.n, f with [0 +: h2.n]}} <= 24'h02_C1_C2;
    $display("before update: n=%h f=%h %h %h", h2.n, f[0], f[1], f[2]);
    #1;
    $display("after update: n=%h f=%h %h %h", h2.n, f[0], f[1], f[2]);
  end
endmodule
