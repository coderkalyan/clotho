// LRM 11.5.1: a write at an index that is x or out of range has no effect, also on the bits of a
// very wide element.
module top;
  logic [299:0] v, m [2], d;
  struct { logic [299:0] w; } s;
  logic [31:0] j = 'x;

  initial begin
    v = '0;
    m = '{'0, '0};
    s.w = '0;
    d = '0;
    v[j] <= 1;
    m[0][j] <= 1;
    s.w[j] <= 1;
    d[j] <= #1 1;
    #2 $display("%b %b %b %b", v === '0, m[0] === '0, s.w === '0, d === '0);
    j = 300;
    v[j] <= 1;
    m[1][j] <= 1;
    s.w[j] <= 1;
    d[j] <= #1 1;
    #2 $display("%b %b %b %b", v === '0, m[1] === '0, s.w === '0, d === '0);
    j = 299;
    s.w = '0;
    m[1][j] <= 1;
    d[j] <= #1 1;
    #2 $display("%b %b", m[1] === {1'b1, 299'b0}, d === {1'b1, 299'b0});

    // Bits at a valid index, and a part that is only partly in range.
    m = '{'0, '0};
    s.w[j] <= 1;
    #1 $display("%b", s.w === {1'b1, 299'b0});
    s.w = '0;
    s.w[j] <= #1 1;
    m[0][j] <= #1 1;
    #2 $display("%b %b", s.w === {1'b1, 299'b0}, m[0] === {1'b1, 299'b0});
    j = 296;
    m[0] = '0;
    m[0][j +: 8] <= 8'hff;
    #1 $display("%b", m[0] === {4'hf, 296'b0});
    j = -4;
    m[0] = '0;
    m[0][int'(j) +: 8] <= 8'hff;
    #1 $display("%b", m[0] === {296'b0, 4'hf});
    j = 'x;
    m[0] = '0;
    s.w = '0;
    m[0][j] <= #1 1;
    s.w[j] <= #1 1;
    #2 $display("%b %b", m[0] === '0, s.w === '0);
  end
endmodule
