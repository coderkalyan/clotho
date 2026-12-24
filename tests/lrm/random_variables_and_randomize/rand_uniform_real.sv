// 18.4.1: a real value is as likely in one half of its interval as in the other.
// Of 1200 draws each half gets 600 on average. A correct simulator fails with
// probability below 1e-28.
class C;
  rand real v;
  constraint k { v > 0.0 && v < 2.0; }
endclass

module top;
  C p = new;
  int ok, low, high;

  initial begin
    repeat (1200) begin
      ok += p.randomize();
      if (p.v < 1.0) low++;
      else high++;
    end
    $display("ok=%0d", ok);
    $display("more than 400: low %0d, high %0d", low > 400, high > 400);
  end
endmodule
