// 11.4.14.4: a range can refer to data unpacked before its array, for the number of its elements and
// their position alike, with `+:` and `-:` (11.5.1) and on a descending array. A dynamic array is
// resized to accommodate the range, also where its end is past the type of its position.
module top;
  byte i, n;
  byte a [0:3];
  byte down [3:0];
  byte b [$];
  byte d [];

  function automatic void clear();
    i = 0;
    n = 0;
    a = '{default: 0};
    down = '{default: 0};
  endfunction
  function automatic void show();
    $display("i %0d n %0d a %h %h %h %h", i, n, a[0], a[1], a[2], a[3]);
  endfunction

  initial begin
    clear(); {>>{i, a with [i : 2]}} = 24'h01AABB; show();
    clear(); {<<8{i, a with [i : 2]}} = 24'hBBAA01; show();
    clear(); {>>{i, n, a with [i +: n]}} = 32'h0102AABB; show();
    clear(); {>>{b, i, a with [i +: 2]}} = 40'h0506010A0B; show();
    $display("%p", b);
    clear(); {>>{i, a with [i -: 2]}} = 24'h02AABB; show();
    clear(); {>>{i, down with [i +: 2]}} = 24'h01CCDD;
    $display("down %h %h %h %h", down[3], down[2], down[1], down[0]);

    i = 127;
    {>>{d with [i +: 2]}} = 16'hAABB;
    $display("size %0d %h %h", d.size(), d[127], d[128]);
  end
endmodule
