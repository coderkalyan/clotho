// 7.10.1, 11.4.1, 11.4.2: += and ++ on a nonexistent element, other than $+1, write
// nothing. The write is ignored with a warning.
module top;
  int q[$] = {1, 2};
  integer i;

  function void show(string tag);
    $display("%s %0d: %0d %0d", tag, q.size(), q[0], q[1]);
  endfunction

  initial begin
    i = 5;
    q[i] += 7;
    show("+= high");
    q[i]++;
    show("++ high");
    i = -1;
    q[i] += 7;
    show("+= negative");
    q[i]++;
    show("++ negative");
    i = 'x;
    q[i] += 7;
    show("+= unknown");
    q[i]++;
    show("++ unknown");
  end
endmodule
