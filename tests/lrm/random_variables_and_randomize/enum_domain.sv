// 18.3: the solver gives an active enum variable only its named constants.
typedef enum bit [2:0] {A = 3'd1, B = 3'd4} ab_e;

class C;
  rand ab_e e;
endclass

module top;
  C p = new;
  int ok, outside_set;

  initial begin
    repeat (40) begin
      ok += p.randomize();
      if (p.e != A && p.e != B) outside_set++;
    end
    $display("ok=%0d outside=%0d", ok, outside_set);
  end
endmodule
