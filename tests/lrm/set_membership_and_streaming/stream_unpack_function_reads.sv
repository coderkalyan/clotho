// Ruling on 11.4.14.4: the body of a function called in a range, and a ref argument, read the old value of an operand.
// An argument passed by value has the new value. n is 1 before each statement and 2 in the stream.
module stream_unpack_function_reads;
  bit [7:0] n;
  bit [7:0] f[0:2];

  function automatic int read_in_body();
    return n;
  endfunction

  function automatic int read_ref(ref bit [7:0] r);
    return r;
  endfunction

  function automatic int read_value(bit [7:0] v);
    return v;
  endfunction

  initial begin
    n = 8'h01;
    {>>{n, f with [0 +: read_in_body()]}} = 24'h02_A1_A2;
    $display("body: n=%h f=%h %h %h", n, f[0], f[1], f[2]);

    f = '{default: 8'h00};
    n = 8'h01;
    {>>{n, f with [0 +: read_ref(n)]}} = 24'h02_B1_B2;
    $display("ref: n=%h f=%h %h %h", n, f[0], f[1], f[2]);

    f = '{default: 8'h00};
    n = 8'h01;
    {>>{n, f with [0 +: read_value(n)]}} = 24'h02_C1_C2;
    $display("value: n=%h f=%h %h %h", n, f[0], f[1], f[2]);

    f = '{default: 8'h00};
    n = 8'h01;
    {>>{n, f with [0 +: read_value(n)]}} <= 24'h02_D1_D2;
    #1;
    $display("value, nonblocking: n=%h f=%h %h %h", n, f[0], f[1], f[2]);
  end
endmodule
