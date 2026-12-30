// An argument of randomize() makes a variable random that is not declared rand. Here it is a
// tolerance, solved for from the values that the center and the left-hand side keep
// (18.11, 11.4.13).
module t;
  class C;
    rand int x, a;
    int b;
    constraint limit { b inside {[-3:3]}; }
    constraint c { x inside {[a +/- b]}; }
  endclass

  C c;
  bit seen[32];
  bit failed;

  initial begin
    c = new;
    c.x = 10;
    c.a = 8;
    repeat (300) begin
      if (c.randomize(b) != 1 || c.x != 10 || c.a != 8) failed = 1;
      if (c.b >= -16 && c.b < 16) seen[c.b + 16] = 1;
      else failed = 1;
    end
    $display("tolerance random, failed: %0d", failed);
    $write("b:");
    foreach (seen[i]) if (seen[i]) $write(" %0d", i - 16);
    $write("\n");
  end
endmodule
