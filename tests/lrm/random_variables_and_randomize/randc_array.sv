// 18.4: every element of a randc array is itself a randc variable.
class C;
  randc bit [3:0] a [2];
endclass

module top;
  C p = new;
  bit [15:0] seen0, seen1;
  int ok;

  initial begin
    repeat (16) begin
      ok += p.randomize();
      seen0[p.a[0]] = 1;
      seen1[p.a[1]] = 1;
    end
    $display("ok=%0d a[0]=%h a[1]=%h", ok, seen0, seen1);
  end
endmodule
