// 4.9.3: a blocking assignment computes the source before it assigns the target, so writing elements of q does not
// change the stream.
module stream_unpack_source_is_operand;
  bit [7:0] n;
  bit [7:0] q[$];

  initial begin
    q = '{8'h02, 8'h10, 8'h20, 8'h30};
    {>>{n, q with [2 +: n]}} = q;
    $display("n=%h q: size=%0d %h %h %h %h",
             n, q.size(), q[0], q[1], q[2], q[3]);
  end
endmodule
