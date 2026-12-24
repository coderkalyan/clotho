// 11.4.14, 11.4.14.2: the size of a stream is that of its operands at run time; slicing and left alignment follow it.
module top;
  typedef struct packed {
    byte hi;
    byte lo;
  } pair_t;
  bit a [];
  byte q [$] = '{8'hAB, 8'hCD};
  byte fx = 8'hCD;
  pair_t pairs [];
  struct {
    byte tag;
    bit payload [];
  } s;
  int r;
  longint l;
  task fill(int n);
    a = new[n];
    foreach (a[i]) a[i] = i[0];
  endtask
  task check(int n);
    fill(n);
    r = {>>{a}};
    $display("%0d bits >> %h", n, r);
    r = {<<1{a}};
    $display("%0d bits <<1 %h", n, r);
    r = {<<3{a}};
    $display("%0d bits <<3 %h", n, r);
    r = {<<16{a}};
    $display("%0d bits <<16 %h", n, r);
  endtask
  initial begin
    check(8);
    check(5);
    check(0);
    fill(4);
    r = {>>{a, q}};
    $display("bits then queue %h", r);
    r = {>>{fx, a}};
    $display("byte then bits %h", r);
    pairs = new[2];
    pairs[0] = 16'h1122;
    pairs[1] = 16'h3344;
    l = {>>{pairs}};
    $display("packed structs %h", l);
    s.tag = 8'hAB;
    s.payload = a;
    l = {>>{s}};
    $display("struct with dynamic member %h", l);
  end
endmodule
