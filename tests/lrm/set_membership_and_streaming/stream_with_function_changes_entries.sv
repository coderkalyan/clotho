// 11.4.14.3, 11.4.14.4: the entries of an associative array that are filled are those whose bits were counted, also if a
// function in a range between the two adds or removes some.
module top;
  byte q [$], n, a [0:3];
  byte aa [int];
  struct { byte aa [int]; } elements [0:1];
  function automatic int add(int v);
    aa[9] = 1;
    elements[1].aa[9] = 1;
    return v;
  endfunction
  function automatic int remove(int v);
    aa.delete();
    return v;
  endfunction
  initial begin
    aa = '{1: 0};
    {>>{q, n, a with [add(int'(n)) +: 1], aa}} = 48'h01_02_03_00_08_07;
    $display("add: q %p n %0d a %p aa %p", q, n, a, aa);
    aa = '{1: 0, 2: 0};
    {>>{q, n, a with [remove(int'(n)) +: 1], aa}} = 48'h04_05_01_06_07_08;
    $display("remove: q %p n %0d a %p aa %p", q, n, a, aa);
    elements[0].aa = '{1: 0};
    elements[1].aa = '{2: 0};
    {>>{q, n, a with [add(int'(n)) +: 1], elements with [0:1]}} = 48'h04_05_01_06_07_08;
    $display("elements: q %p n %0d a %p %p %p", q, n, a, elements[0].aa, elements[1].aa);
  end
endmodule
