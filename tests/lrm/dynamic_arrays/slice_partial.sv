// 7.4.5: in a slice partly outside the array, each position follows the invalid-index
// rule by itself. The LRM states this for vectors only (11.5.1); for unpacked arrays it
// rests on ruling D1.
module test;
  logic [3:0] d[];
  logic [3:0] f[2];
  int i;
  initial begin
    d = new[4];
    d[0] = 4'd1;
    d[1] = 4'd2;
    d[2] = 4'd3;
    d[3] = 4'd4;
    f = d[3:4];
    $display("read constant %b %b", f[0], f[1]);
    i = 3;
    f = d[i +: 2];
    $display("read above %b %b", f[0], f[1]);
    i = -1;
    f = d[i +: 2];
    $display("read below %b %b", f[0], f[1]);
    f[0] = 4'd8;
    f[1] = 4'd9;
    d[3:4] = f;
    $display("write constant %0d: %0d %0d %0d %0d", d.size(), d[0], d[1], d[2], d[3]);
    d[i +: 2] = f;
    $display("write below %0d: %0d %0d %0d %0d", d.size(), d[0], d[1], d[2], d[3]);
    f[0] = 4'd5;
    i = 3;
    d[i +: 2] = f;
    $display("write above %0d: %0d %0d %0d %0d", d.size(), d[0], d[1], d[2], d[3]);
    d = new[5](d);
    $display("grown %b", d[4]);
  end
endmodule
