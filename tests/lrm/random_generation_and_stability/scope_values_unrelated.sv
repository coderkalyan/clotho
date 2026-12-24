// 18.12, 18.5.9: all combinations of values are possible, so two arguments, two
// elements of an array and two words of a wide variable are unrelated. Every
// bit of their difference is seen as 1 and as 0.
module top;
  bit [31:0] x, y;
  bit [31:0] m [4];
  bit [99:0] w;
  bit [31:0] diff [5];
  bit [31:0] seen_1 [5];
  bit [31:0] seen_0 [5];

  initial begin
    repeat (200) begin
      void'(std::randomize(x, y, m, w));
      diff[0] = x ^ y;
      diff[1] = m[0] ^ m[1];
      diff[2] = m[1] ^ m[2];
      diff[3] = m[2] ^ m[3];
      diff[4] = w[63:32] ^ w[31:0];
      for (int i = 0; i < 5; i++) begin
        seen_1[i] |= diff[i];
        seen_0[i] |= ~diff[i];
      end
    end
    $display("two arguments: %h %h", seen_1[0], seen_0[0]);
    $display("elements 0 and 1: %h %h", seen_1[1], seen_0[1]);
    $display("elements 1 and 2: %h %h", seen_1[2], seen_0[2]);
    $display("elements 2 and 3: %h %h", seen_1[3], seen_0[3]);
    $display("words of a variable: %h %h", seen_1[4], seen_0[4]);
  end
endmodule
