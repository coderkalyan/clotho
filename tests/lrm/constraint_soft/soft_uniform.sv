// A soft constraint that is kept gives the distribution of a hard one: the five solutions are
// equally likely, so g is 1 in a fifth of the calls (18.5.13.1, 18.5.9).
module t;
  class C;
    rand bit g;
    rand bit [1:0] x;
    constraint c { soft g -> x == 0; }
  endclass

  C c;
  int count;
  bit ok;

  // By the Hoeffding bound a count of 4000 calls is this far from its expected value with
  // probability below 5e-9.
  function automatic bit near(int n, int expected);
    return n > expected - 200 && n < expected + 200;
  endfunction

  initial begin
    c = new;
    ok = 1;
    repeat (4000) begin
      if (c.randomize() != 1) ok = 0;
      count += c.g;
    end
    if (!near(count, 800)) ok = 0;
    if (ok) $display("uniform: ok");
    else $display("uniform: wrong");
  end
endmodule
