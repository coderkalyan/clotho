// A dist variable that decides the size of an array is chosen together with the size, so its
// weights hold over all calls, and they count once (18.5.3, 18.5.7.1, 18.5.9).
module t;
  class C;
    rand bit pay[];
    rand bit ack;
    constraint k {
      ack dist {0 := 1, 1 := 1};
      if (ack) pay.size() == 4; else pay.size() inside {[1:100]};
    }
  endclass

  C c;
  int ones, zeros_at_4, first_ones;
  int quarter[4];  // calls with ack=0 and a size in 1..25, 26..50, 51..75, 76..100
  bit illegal;

  // By the Hoeffding bound a count of 4000 calls is this far from its expected value with
  // probability below 5e-9.
  function automatic bit near(int n, int expected);
    return n > expected - 200 && n < expected + 200;
  endfunction

  // ack is 1 in 1/2 of the calls. It would be 1 in 1/200 if the size were chosen uniformly before
  // ack, and in 101/400 if the weights were applied again once the size is 4.
  //
  // ack=0 with size 4 has probability 1/200, which is 20 calls. None, or 80 or more, has
  // probability below 5e-9.
  initial begin
    c = new;
    repeat (4000) begin
      if (c.randomize() != 1) illegal = 1;
      else if (c.pay.size() < 1 || c.pay.size() > 100) illegal = 1;
      else begin
        if (c.ack) begin
          ones++;
          if (c.pay.size() != 4) illegal = 1;
        end
        else begin
          quarter[(c.pay.size() - 1) / 25]++;
          if (c.pay.size() == 4) zeros_at_4++;
        end
        if (c.pay[0]) first_ones++;
      end
    end
    if (illegal) $display("a call failed or broke a constraint");
    if (near(ones, 2000)) $display("ack: ok");
    else $display("ack: 1 in %0d calls, not about 2000", ones);
    if (zeros_at_4 > 0 && zeros_at_4 < 80) $display("ack=0 with size 4: ok");
    else $display("ack=0 with size 4: %0d calls, not about 20", zeros_at_4);
    if (near(quarter[0], 500) && near(quarter[1], 500) && near(quarter[2], 500)
        && near(quarter[3], 500)) $display("sizes with ack=0: ok");
    else $display("sizes with ack=0: %0d %0d %0d %0d, not about 500 each",
                  quarter[0], quarter[1], quarter[2], quarter[3]);
    if (near(first_ones, 2000)) $display("elements: ok");
    else $display("elements: pay[0] is 1 in %0d calls, not about 2000", first_ones);
  end
endmodule
