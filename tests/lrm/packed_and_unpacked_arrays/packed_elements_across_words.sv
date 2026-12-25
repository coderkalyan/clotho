module top;
  logic [9:0][12:0] p, w;
  logic [12:0] v [0:9] = '{13'd37, 13'd738, 13'd1439, 13'd2140, 13'd2841,
                           13'd3542, 13'd4243, 13'd4944, 13'd5645, 13'd6346};
  int i;
  initial begin
    p = {13'd6346, 13'd5645, 13'd4944, 13'd4243, 13'd3542,
         13'd2841, 13'd2140, 13'd1439, 13'd738, 13'd37};
    $write("elements read");
    for (i = 0; i < 10; i++) $write(" %0d", p[i]);
    $write("\nslices read ");
    for (i = 0; i < 8; i++)
      $write("%b", p[i +: 3] === {v[i + 2], v[i + 1], v[i]});
    for (i = 0; i < 10; i++) w[i] = v[i];
    $write("\nelements written %b", w === p);
    w = '0;
    w[9] = v[9];
    for (i = 0; i < 9; i += 3) w[i +: 3] = {v[i + 2], v[i + 1], v[i]};
    $write("\nslices written %b", w === p);
    w = '0;
    i = 4;
    w[i] = 13'h1FFF;
    $display("\none element %h", w);
  end
endmodule
