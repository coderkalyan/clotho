// 11.4.14.4, 11.5.1: [i -: j] selects the j elements that end at i, here with both values from the stream.
module stream_unpack_range_forms;
  bit [7:0] i, j;
  bit [7:0] f[0:7];

  initial begin
    {>>{i, j, f with [i -: j]}} = 32'h07_02_D1_D2;
    $display("[p -: n]: %h %h %h %h %h %h %h %h",
             f[0], f[1], f[2], f[3], f[4], f[5], f[6], f[7]);
  end
endmodule
