// A foreach whose array is found by the number of elements of a random array is expanded once
// that size is chosen, so a dist in it applies to the elements of the array found then
// (18.5.3, 18.5.7.1).
module t;
  class S;
    int q[$];
  endclass

  class C;
    S h[2];
    rand bit a[];
    rand bit b[];
    rand bit [1:0] x[2];
    constraint sizes { a.size() inside {[1:2]}; }
    constraint each {
      foreach (h[$size(a)-1].q[i]) {
        x[h[$size(a)-1].q[i]] dist {1 := 1, 2 := 3};
        b.size() == x[h[$size(a)-1].q[i]];
      }
    }
    function new;
      foreach (h[k]) begin
        h[k] = new;
        h[k].q.push_back(k);
      end
    endfunction
  endclass

  C c;
  int ones[2], calls[2], other[4];
  bit illegal;

  // By the Hoeffding bound a count of 4000 calls is this far from its expected value with
  // probability below 5e-9.
  function automatic bit near(int n, int expected);
    return n > expected - 200 && n < expected + 200;
  endfunction

  // a has 1 or 2 elements equally often, and the loop constrains x[a.size()-1]: that element is 1
  // in 1/4 of the calls, b has as many elements, and the other element of x is uniform.
  initial begin
    c = new;
    repeat (4000) begin
      if (c.randomize() != 1) illegal = 1;
      else begin
        automatic int at = c.a.size() - 1;
        calls[at]++;
        if (c.b.size() != c.x[at]) illegal = 1;
        if (c.x[at] == 1) ones[at]++;
        else if (c.x[at] != 2) illegal = 1;
        other[c.x[1 - at]]++;
      end
    end
    if (illegal) $display("a call failed or broke a constraint");
    if (near(calls[0], 2000)) $display("sizes: ok");
    else $display("sizes: %0d of 4000 calls have one element, not about 2000", calls[0]);
    if (near(ones[0] + ones[1], 1000)) $display("weights: ok");
    else $display("weights: %0d of 4000 calls have a 1, not about 1000", ones[0] + ones[1]);
    if (near(other[0], 1000) && near(other[1], 1000) && near(other[2], 1000)
        && near(other[3], 1000)) $display("other element: ok");
    else $display("other element: %0d %0d %0d %0d, not about 1000 each",
                  other[0], other[1], other[2], other[3]);
  end
endmodule
