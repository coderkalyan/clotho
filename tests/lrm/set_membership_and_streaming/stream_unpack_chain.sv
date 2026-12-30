// 11.4.14.4: a range can refer to data unpacked before its array. Each range here takes its size from the operand
// just before it, and q[$] is the last element of the resized q.
module stream_unpack_chain;
  bit [7:0] n;
  bit [7:0] a[];
  bit [7:0] q[$];
  bit [7:0] c[];

  initial begin
    n = 8'h01;
    a = '{8'h04};
    q = '{8'h07};
    {>>{n, a with [0 +: n], q with [0 +: a[n - 1]], c with [0 : q[$]]}}
        = 64'h02_09_03_05_06_01_C1_C2;
    $display("n=%h", n);
    $display("a: size=%0d %h %h", a.size(), a[0], a[1]);
    $display("q: size=%0d %h %h %h", q.size(), q[0], q[1], q[2]);
    $display("c: size=%0d %h %h", c.size(), c[0], c[1]);
  end
endmodule
