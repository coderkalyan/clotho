// 18.16: one x or z bit makes the whole weight count as zero, although other
// bits of it are 1.
module top;
  logic [3:0] w;
  int n[2];

  initial begin
    w = 4'b100x;
    repeat (50)
      randcase
        w : n[0]++;
        1 : n[1]++;
      endcase
    $display("x bit: %0d %0d", n[0], n[1]);

    n[0] = 0;
    n[1] = 0;
    w = 4'b100z;
    repeat (50)
      randcase
        w : n[0]++;
        1 : n[1]++;
      endcase
    $display("z bit: %0d %0d", n[0], n[1]);
  end
endmodule
