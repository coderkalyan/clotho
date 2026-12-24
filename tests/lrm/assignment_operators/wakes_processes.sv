// 11.3.6, 11.4.1, 11.4.2, 4.9.3: every form is a blocking assignment, so it triggers events.
// 9.4.2: only a change of value is an event.
module top;
  int a, b;
  logic [7:0] v = 8'h0f;
  bit c;
  logic [7:0] n = 8'hff;
  bit woke, c_woke, n_woke;
  always @(a) woke = 1;
  always @(v) woke = 1;
  always @(c) c_woke = 1;
  always @(n) n_woke = 1;
  initial begin
    #1 a++;
    #1 $display("a++ %0d", woke);
    woke = 0;
    a += 2;
    #1 $display("a += 2 %0d", woke);
    woke = 0;
    b = (a = 9);
    #1 $display("(a = 9) %0d", woke);
    woke = 0;
    b = a--;
    #1 $display("b = a-- %0d", woke);
    woke = 0;
    a |= 0;
    #1 $display("a |= 0 %0d", woke);
    woke = 0;
    v[3:0]++;
    #1 $display("v[3:0]++ %0d", woke);
    {c, n} += 1;
    #1 $display("{c, n} += 1 %0d %0d", c_woke, n_woke);
  end
endmodule
