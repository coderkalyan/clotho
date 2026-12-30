// 11.4.14.4: the range in a with is evaluated immediately before its array is unpacked, and only then,
// whether the call in it gives the number of elements or their position. A second evaluation of a
// position would select other elements.
module top;
  int calls = 0;
  int at = 0;
  byte d [];
  byte last;
  byte a [0:3];
  byte b [$], q [$];
  function automatic int count();
    calls++;
    return 2;
  endfunction
  function automatic int pos();
    calls++;
    at++;
    return at;
  endfunction
  function automatic void clear();
    calls = 0;
    at = 0;
    a = '{default: 0};
  endfunction
  function automatic void show();
    $display("%h %h %h %h calls %0d", a[0], a[1], a[2], a[3], calls);
  endfunction
  initial begin
    {>>{d with [0 +: count()], last}} = 24'h112233;
    $display("size %0d last %h", d.size(), last);
    $display("calls %0d", calls);

    clear(); {>>{a with [pos() : 2]}} = 16'hAABB; show();
    clear(); {>>{a with [pos() +: 2]}} = 16'hAABB; show();
    clear(); {>>{a with [pos() -: 2]}} = 16'hAABB; show();
    clear(); {>>{a with [pos()]}} = 8'hAA; show();
    clear(); {<<8{a with [pos() : 2]}} = 16'hBBAA; show();
    clear(); {>>{b, a with [pos() +: 2]}} = 32'h05060A0B; show();
    $display("%p", b);

    a = '{8'h10, 8'h20, 8'h30, 8'h40};
    calls = 0;
    at = 0;
    q = {>>{a with [pos() : 2]}};
    $display("%p calls %0d", q, calls);
  end
endmodule
