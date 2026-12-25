// 21.2.1.1, 21.3.2: %u writes 4 bytes and %z 8 bytes for a 32-bit value, zero bytes
// included. Only one byte is not zero, so the byte order does not matter.
module fwrite_unformatted_zeros;
  int fd, c, count, zeros, sum;

  initial begin
    fd = $fopen("file_output_fwrite_unformatted_zeros.bin", "wb");
    $fwrite(fd, "%u", 32'h01000000);
    $fwrite(fd, "%z", 32'h0);
    $fclose(fd);
    fd = $fopen("file_output_fwrite_unformatted_zeros.bin", "rb");
    c = $fgetc(fd);
    while (c != -1) begin
      count++;
      if (c == 0) zeros++;
      sum += c;
      c = $fgetc(fd);
    end
    $fclose(fd);
    $display("bytes %0d, zero %0d, sum %0d", count, zeros, sum);
  end
endmodule
