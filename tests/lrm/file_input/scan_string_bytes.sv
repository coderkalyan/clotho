// 21.3.4.3 with 5.9: %s fills an unpacked array of byte from its left bound. A
// longer array is filled with zeros; a shorter one keeps the first characters.
module top;
  byte d [2:0];
  byte l [0:3];
  byte n [0:1];
  integer code;
  initial begin
    code = $sscanf("abc", "%s", d);
    $display("descending %0d %h %h %h", code, d[2], d[1], d[0]);
    l = '{default: 8'h2e};
    code = $sscanf("ab", "%s", l);
    $display("longer %0d %h %h %h %h", code, l[0], l[1], l[2], l[3]);
    code = $sscanf("hello", "%s", n);
    $display("shorter %0d %h %h", code, n[0], n[1]);
  end
endmodule
