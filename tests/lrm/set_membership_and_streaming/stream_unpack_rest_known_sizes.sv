// Ruling on 11.4.14.4: a queue without a range leaves room for each later range whose size does not depend on the
// queue or on an operand between them. m is unpacked before q. t is unpacked after b, so b uses its old value.
module stream_unpack_rest_known_sizes;
  bit [7:0] m, t;
  bit [7:0] q[$];
  bit [7:0] a[];
  bit [7:0] b[];

  initial begin
    m = 8'h01;
    t = 8'h01;
    {>>{m, q, a with [0 +: m], b with [0 +: t], t}} = 56'h02_11_12_A1_A2_B1_09;
    $display("m=%h", m);
    $display("q: size=%0d %h %h", q.size(), q[0], q[1]);
    $display("a: size=%0d %h %h", a.size(), a[0], a[1]);
    $display("b: size=%0d %h", b.size(), b[0]);
    $display("t=%h", t);
  end
endmodule
