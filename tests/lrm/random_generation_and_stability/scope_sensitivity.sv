// 9.4.2.2, 18.12: @* waits on every variable that the statement names or passes to a
// call, an argument of std::randomize() that its constraints name among them. An argument
// is so named as a whole, by a bit of it or by an element of it.
module top;
  int y, x, runs;
  bit [3:0] p, q, bits;
  int a[2], elements;

  always @* begin
    void'(std::randomize(y) with { y == x + 1; });
    runs++;
  end

  always @* begin
    void'(std::randomize(p) with { p[0] == q[0]; p[3:1] == 0; });
    bits++;
  end

  always @* begin
    void'(std::randomize(a) with { a[0] == x; a[1] == x; });
    elements++;
  end

  initial begin
    #1 x = 4;
    #1 q = 1;
    #1 $display("%0d %0d %0d %0d", y, runs, p, elements);
    y = 0;
    p = 6;
    a[1] = 9;
    #1 $display("%0d %0d %0d %0d %0d", y, runs, p, a[1], elements);
  end
endmodule
