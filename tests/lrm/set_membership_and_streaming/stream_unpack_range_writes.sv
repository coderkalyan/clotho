// Ruling on 11.4.14.4: what a range writes to an operand, in a called function or with n++, is overwritten by the
// unpacked value. n++ has the unpacked value of n.
module stream_unpack_range_writes;
  bit [7:0] n;
  bit [7:0] f[0:2];

  function automatic int write_operands(bit [7:0] v);
    n = 8'h99;
    f[0] = 8'h99;
    return v;
  endfunction

  initial begin
    n = 8'h01;
    {>>{n, f with [0 +: write_operands(n)]}} = 24'h02_A1_A2;
    $display("function: n=%h f=%h %h %h", n, f[0], f[1], f[2]);

    f = '{default: 8'h00};
    n = 8'h01;
    {>>{n, f with [0 +: n++]}} = 24'h02_B1_B2;
    $display("n++: n=%h f=%h %h %h", n, f[0], f[1], f[2]);

    f = '{default: 8'h00};
    n = 8'h01;
    {>>{n, f with [0 +: n++]}} <= 24'h02_C1_C2;
    #1;
    $display("n++, nonblocking: n=%h f=%h %h %h", n, f[0], f[1], f[2]);
  end
endmodule
