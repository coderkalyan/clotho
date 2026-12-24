// 18.4.1: a 4-state rand variable that holds x gets a known value, a number of
// its range.
class C;
  rand logic [7:0] v;
  rand integer n;
endclass

module top;
  C p = new;
  int ok, unknown_v, unknown_n;

  initial begin
    repeat (50) begin
      p.v = 'x;
      p.n = 'x;
      ok += p.randomize();
      if ($isunknown(p.v)) unknown_v++;
      if ($isunknown(p.n)) unknown_n++;
    end
    $display("ok=%0d unknown v=%0d n=%0d", ok, unknown_v, unknown_n);
  end
endmodule
