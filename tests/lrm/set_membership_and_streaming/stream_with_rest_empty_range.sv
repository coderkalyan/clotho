// Ruling on 11.4.14.4: nothing is set aside for a range whose size comes from the queue that takes the remaining bits,
// or from an operand between them. That is an error only if the range needs bits, and an empty range needs none.
module top;
  typedef struct { byte tag; byte len; } header_t;
  header_t h;
  byte n, m;
  byte q [$];
  byte a [], b [];
  initial begin
    n = 1;
    m = 2;
    b = '{8'h21};
    {>>{q, n, a with [0 +: m], b with [0 +: n]}} = 40'h11_12_00_A1_A2;
    $display("between: q %0d: %h %h n %h a %0d: %h %h b %0d: %h",
             q.size(), q[0], q[1], n, a.size(), a[0], a[1], b.size(), b[0]);
    q = '{8'h01};
    {>>{q, b with [0 +: q[0]]}} = 16'h00_31;
    $display("itself: q %0d: %h %h b %0d: %h", q.size(), q[0], q[1], b.size(), b[0]);
    h.len = 1;
    {>>{q, h, b with [0 +: h.len]}} = 32'h11_12_77_00;
    $display("member: q %0d: %h %h h %h %h b %0d: %h",
             q.size(), q[0], q[1], h.tag, h.len, b.size(), b[0]);
  end
endmodule
