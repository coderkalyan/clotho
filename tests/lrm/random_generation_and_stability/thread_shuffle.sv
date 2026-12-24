// 18.14, 18.14.2: shuffle() draws from the RNG of the calling thread.
module top;
  typedef int arr_t [32];
  process p;
  arr_t   a, b, c;

  initial begin
    p = process::self();
    foreach (a[i]) a[i] = i;
    b = a;
    c = a;
    p.srandom(5);
    a.shuffle();
    p.srandom(5);
    b.shuffle();
    p.srandom(6);
    c.shuffle();
    $display("same seed, same order: %b", a == b);
    $display("another seed, another order: %b", a != c);
  end
endmodule
