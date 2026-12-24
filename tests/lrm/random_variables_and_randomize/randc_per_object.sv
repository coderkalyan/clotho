// 18.4.2: a randc variable that is not static has its own sequence in each
// object, so interleaved calls on two objects do not disturb each other.
class C;
  randc bit [3:0] c;
endclass

module top;
  C a = new;
  C b = new;
  bit [15:0] seen_a, seen_b;
  int ok;

  initial begin
    repeat (16) begin
      ok += a.randomize();
      ok += b.randomize();
      seen_a[a.c] = 1;
      seen_b[b.c] = 1;
    end
    $display("ok=%0d a=%h b=%h", ok, seen_a, seen_b);
  end
endmodule
