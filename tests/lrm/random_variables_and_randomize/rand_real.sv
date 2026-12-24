// 18.4: a variable of any real type can be rand, and so can an array of them.
// The interval holds no integer, so a solver that rounds cannot satisfy it.
class C;
  rand real r;
  rand shortreal s;
  rand real a [2];
  constraint kr { r > 1.25; r < 1.5; }
  constraint ks { s > 1.25; s < 1.5; }
  constraint ka { foreach (a[i]) a[i] > 1.25 && a[i] < 1.5; }
endclass

module top;
  C p = new;
  int ok, in_r, in_s, in_a0, in_a1;

  initial begin
    repeat (10) begin
      ok += p.randomize();
      if (p.r > 1.25 && p.r < 1.5) in_r++;
      if (p.s > 1.25 && p.s < 1.5) in_s++;
      if (p.a[0] > 1.25 && p.a[0] < 1.5) in_a0++;
      if (p.a[1] > 1.25 && p.a[1] < 1.5) in_a1++;
    end
    $display("ok=%0d", ok);
    $display("real: inside=%0d", in_r);
    $display("shortreal: inside=%0d", in_s);
    $display("elements: inside=%0d %0d", in_a0, in_a1);
  end
endmodule
