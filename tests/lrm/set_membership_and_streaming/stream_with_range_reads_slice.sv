// 11.4.14.4, 7.4.5: a range reads an element or a slice of an array that was unpacked through a slice or as a whole.
module top;
  typedef struct { byte d [0:3]; byte k; } record_t;
  record_t r;
  byte f [0:3];
  byte down [3:0];
  byte grid [2:0][1:0];
  byte pair [0:1] = '{3, 4};
  byte a [0:1];
  function automatic void show(string name);
    $display("%s %h %h", name, a[0], a[1]);
    a = '{default: 0};
  endfunction
  initial begin
    {>>{f[2:3], a with [0 +: f[3]]}} = 32'h01_02_A1_A2;
    show("element");
    {>>{down[3:2], a with [0 +: down[2]]}} = 32'h01_02_B1_B2;
    show("descending");
    {>>{grid[2:1], a with [0 +: grid[1][0]]}} = 48'h01_01_01_02_C1_C2;
    show("rows");
    {>>{r.d[0:1], a with [0 +: r.d[1]]}} = 32'h01_02_D1_D2;
    show("member");
    {>>{f, a with [0 +: ((f[2:3] == pair) ? 2 : 1)]}} = 48'h01_02_03_04_E1_E2;
    show("slice of the whole");
    f = '{1, 2, 3, 4};
    {>>{f[0:1], a with [0 +: ((f[2:3] == pair) ? 2 : 1)]}} = 32'h07_08_F1_F2;
    show("slice beside it");
  end
endmodule
